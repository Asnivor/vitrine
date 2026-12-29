// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 1999-2011 Philip Kendall, Darren Salt
// Copyright (C) 2012 Alex Badea
// Derived from: Fuse @ a624495c5e
//               peripherals/cobra_fdc.c, by Alex Badea (github.com/vamposdecampos/fuse-emulator-svn): the ports
//               and what is wired to the CTC
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/zxspectrum/hardware/disk_controllers.h"
#include "devices/io/z80ctc/z80ctc.h"

#include <cstdint>
#include <functional>

namespace vitrine::cores::zx {

// The CoBra's floppy board: an Intel 8272 (A1 low; A3 chooses status or data) and a Z80 CTC (A2 low; A4 and A3 the
// channel). There is no DMA: the 8272's INT, which comes with every byte, clocks channel 0, whose zero counts clock
// channel 1 and those channel 2, whose zero count is the 8272's TC. Channel 3 counts the video's frames. The drives'
// motors run all the time. The two drives are the 8272's units 2 and 3; CP/M takes units 0 and 1 for single-density
// ones.
class CobraDisk final : public FloppyController {
public:
  CobraDisk(std::function<std::int64_t()> cycles, std::int64_t clock_hz);
  [[nodiscard]] devices::FloppyDrive* second_drive() override { return &second_; }
  bool read_port(std::uint16_t port, int& value) override;
  bool write_port(std::uint16_t port, std::uint8_t value) override;
  void sync_state(emu::StateArchive& ar) override;
  void reset() override;

  // At the end of every instruction: both chips as far as now, with the video's frame signal as it stands.
  void run(bool frame_signal);
  [[nodiscard]] bool interrupt() const { return ctc_.interrupt_request(); }
  [[nodiscard]] std::uint8_t acknowledge() { return ctc_.acknowledge(); }
  void reti() { ctc_.reti(); }

private:
  [[nodiscard]] bool busy() const override { return fdc_.active(); }
  void run_controller();
  void zero_count(int channel, std::int64_t cycle);
  void byte_moved();

  devices::Upd765 fdc_;
  devices::Z80Ctc ctc_;
  bool ending_ = false; // TC is high, and the last byte still to be read or written
  devices::FloppyDrive second_{devices::FloppyDriveProfile::kFloppy35};
};

} // namespace vitrine::cores::zx
