// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::trs80 {

// The Model I's Expansion Interface disk controller (an FD1771 at &37EC-&37EF, its registers memory-mapped)
// or the Model III's (an FD1793 at ports &F0-&F3, driven by the &F4 latch). The drives are 5.25"
// single-sided 40-track mechanisms; the controller's own clock is 1 MHz, while the chip's timing in
// the emulation is counted in the machine's CPU cycles.
class Disk final : public devices::FdcHost {
public:
  // (the Model 4's is the Model III's controller, its drives double sided as the 4D's were)
  // (the LNW80's is the Model I's, with an FD1791 beside the FD1771 for double density)
  // (the Genies' is the Model I's, in EACA's Expander)
  // (the Aster CT-80's is the Model I's with both chips, for 80-track double-sided drives)
  enum class Machine { ModelI, ModelIII, Model4, Genie, Lnw80, Aster };

  Disk(Machine machine, std::int64_t cpu_hz);

  void set_drive_count(int n) { drive_count_ = n < 2 ? 1 : 2; }
  [[nodiscard]] int drive_count() const { return drive_count_; }

  // &37EC-&37EF (offset 0-3): the command/status, track, sector and data registers.
  std::uint8_t read(std::int64_t cycle, int reg);
  void write(std::int64_t cycle, int reg, std::uint8_t value);
  // A register as a read would give it, without side effects (the debugger's view).
  [[nodiscard]] std::uint8_t peek(int reg) const { return fdc_.peek(reg & 3); }
  // The Model I's &37E0-&37E3 latch (bits 0-3 the drive, bit 4 the side); the Model III's &F4.
  void select_model1(std::int64_t cycle, std::uint8_t value);
  void select_model3(std::int64_t cycle, std::uint8_t value);

  void catch_up(std::int64_t cycle);
  void reset(std::int64_t cycle);
  [[nodiscard]] bool busy() const { return fdc_.busy() || fdc_.motor_on(); }
  [[nodiscard]] bool selected_motor() const;
  [[nodiscard]] devices::FloppyDrive& drive(int d) { return drives_[static_cast<std::size_t>(d & 1)]; }
  [[nodiscard]] const devices::FloppyDrive& drive(int d) const { return drives_[static_cast<std::size_t>(d & 1)]; }

  // Wired by the core: a command ended (INTRQ) — the Model I's interrupt, the Model III's NMI.
  std::function<void(bool)> interrupt;
  std::function<void(bool)> data_request;
  void on_fdc_interrupt(bool state) override {
    if (interrupt) {
      interrupt(state);
    }
  }
  void on_fdc_data_request(bool state) override {
    if (data_request) {
      data_request(state);
    }
  }

  void sync_state(emu::StateArchive& ar);

private:
  [[nodiscard]] bool memory_mapped() const {
    return machine_ == Machine::ModelI || machine_ == Machine::Genie || two_controllers();
  }
  [[nodiscard]] bool two_controllers() const { return machine_ == Machine::Lnw80 || machine_ == Machine::Aster; }
  // Which of the two controllers answers. They are one chip here, whose registers the two then share.
  void set_double_density(bool on);

  devices::Wd1772 fdc_;
  std::array<devices::FloppyDrive, 2> drives_;
  int drive_count_ = 1;
  Machine machine_;
  bool double_density_ = false;  // the LNW80's and the CT-80's
  std::uint8_t select_ = 0;      // its last write to the drive select
  std::int64_t last_ = 0;
};

} // namespace vitrine::cores::trs80
