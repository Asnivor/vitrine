// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Epson's TF-20 disk unit, run by its own program: a Z80 at 4 MHz with 64K, a uPD765, a uPD7201 for the serial line, and
// two 5.25" drives. A 2K ROM loads the rest of the program from the disk in the first drive (BOOT80.SYS), so without a
// system disk in it the unit doesn't answer. epson_drives.h has the same unit without its program.
//
// Written from MAME's description of the hardware (bus/epson_sio/tf20.cpp, Dirk Best, GPL-2.0-or-later) and the ROM.

#pragma once

#include "cores/shared/disk_station.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/z80dart/z80dart.h"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace vitrine::cores {

class EpsonTf20 final : public DiskDrives {
public:
  // The clock of the serial line, sixteen to a bit at 38,400 baud. The machines on it have the same.
  static constexpr int kSerialHz = 614'400;
  static constexpr std::size_t kRomSize = 0x800;
  static constexpr std::uint8_t kFirstAddress = 0xF0;  // its switches: drives A and B
  static constexpr std::uint8_t kSecondAddress = 0xF1; // C and D, of a second unit that hangs on the first

  explicit EpsonTf20(std::span<const std::uint8_t> rom, std::uint8_t address = kFirstAddress,
                     std::size_t first_slot = 0);

  // Switches it on.
  void power_on();
  // Runs it for one clock of the serial line, whose two inputs are as given.
  void run_clock(bool receive_line, bool select_line);
  // What it puts on the line: the data, and the other line, which is high while it is ready.
  [[nodiscard]] bool send_line() const { return sending_ == 0 || (shift_ & 1) != 0; }
  [[nodiscard]] bool answer_line() const { return (serial_.wr(0, 5) & kDtr) != 0; }

  [[nodiscard]] bool busy() const override { return fdc_.active(); }
  void sync_state(emu::StateArchive& archive, std::string_view name = "epson_tf20");

private:
  static constexpr std::uint8_t kDtr = 0x80; // in the serial chip's register 5
  struct Link {
    EpsonTf20* unit_;
    std::uint8_t FetchMemory(std::uint16_t address) { return ReadMemory(address); }
    std::uint8_t ReadMemory(std::uint16_t address);
    void WriteMemory(std::uint16_t address, std::uint8_t value);
    std::uint8_t ReadHardware(std::uint16_t port);
    void WriteHardware(std::uint16_t port, std::uint8_t value);
    std::uint8_t FetchDB() { return 0; }
    void OnExecFetch(std::uint16_t /*address*/) {}
    void IRQCallback() {}
    void NMICallback() {}
    void IRQACKCallback() {}
  };

  void receive(bool level);

  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, 0x10000> ram_{};
  devices::Z80<Link> cpu_{Link{this}};
  devices::Upd765 fdc_;
  devices::Z80Dart serial_; // a uPD7201, the same but for modes that aren't used here
  bool rom_off_ = false;
  std::uint8_t address_ = kFirstAddress;
  std::int64_t time_ = 0; // in the processor's clocks
  std::uint32_t part_ = 0; // of one
  // the character that is coming, and the one that goes out
  std::uint8_t in_ = 0;
  std::uint32_t in_clock_ = 0; // since its start bit began; 0: none
  std::uint32_t shift_ = 0;
  std::uint32_t sending_ = 0; // the clocks left of it
};

} // namespace vitrine::cores
