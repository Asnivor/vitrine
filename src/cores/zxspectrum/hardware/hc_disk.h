// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 1999-2011 Philip Kendall, Darren Salt
// Copyright (C) 2012 Alex Badea
// Derived from: Fuse @ b505ad2a24
//               peripherals/if1_fdc.c, by Alex Badea (github.com/vamposdecampos/fuse-emulator-svn): the ports
//               and the timer
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/zxspectrum/hardware/disk_controllers.h"

#include <cstdint>
#include <functional>

namespace vitrine::cores::zx {

// ICE Felix's: an Intel 8272 at &85 (status) and &87 (data), and a latch at &07 (and &05): bit 0 the controller's TC,
// bits 1 and 2 the two drives, bit 3 holds them selected and bit 4 low is the controller's RESET. The drives (their
// motors too) stay selected for 1.7 seconds after bit 3 goes low: a 555 timer, whose output is read at the latch's port
// (bit 0 low while it runs or is held).
class HcDisk final : public FloppyController {
public:
  HcDisk(std::function<std::int64_t()> cycles, std::int64_t clock_hz);
  [[nodiscard]] devices::FloppyDrive* second_drive() override { return &second_; }
  bool read_port(std::uint16_t port, int& value) override;
  bool write_port(std::uint16_t port, std::uint8_t value) override;
  void sync_state(emu::StateArchive& ar) override;
  void reset() override;

private:
  [[nodiscard]] bool busy() const override { return fdc_.active(); }
  void catch_up_all();
  void write_latch(std::uint8_t value);
  void select(bool first, bool second);

  devices::Upd765 fdc_;
  devices::FloppyDrive second_{devices::FloppyDriveProfile::kFloppy35};
  std::int64_t hold_cycles_;
  std::int64_t release_at_ = 0; // when the timer runs out; 0: it isn't running
  std::uint8_t latch_ = 0;
};

} // namespace vitrine::cores::zx
