// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/at_keys.h"
#include "cores/ql/keyboard_line.h"
#include "cores/shared/parallel_printer.h"
#include "devices/io/mc6821/pia6821.h"
#include "devices/rtc/mc146818/mc146818.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/scsi/bus_disk/scsi_bus_disk.h"
#include "emu/core.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::ql {

// The board that CST put on a QL's to make the Thor 8: 512K of RAM, a ROM with its drivers, a WD1772 for two 3.5"
// drives, a PC AT's keyboard on a 6850, a mouse and a printer on a 6821, a clock and a SCSI port. From the circuit
// diagrams in CST's technical guide (docs/ql.md).
class ThorBoard {
  // The keys are an American keyboard's, but for a pound sign.
  class KeyCaps final : public emu::OnScreenKeyboard {
  public:
    explicit KeyCaps(const ibmpc::AtKeys& keys) : keys_(keys) {}
    [[nodiscard]] std::vector<emu::KeyboardRow> keyboard_layout() const override;
    [[nodiscard]] emu::KeyboardStyle keyboard_style() const override { return keys_.keyboard_style(); }

  private:
    const ibmpc::AtKeys& keys_;
  };

public:
  static constexpr std::size_t kRomSize = 32 * 1024;
  static constexpr std::size_t kRamSize = 512 * 1024;

  ThorBoard(emu::ControllerDefinition& controller, std::vector<std::uint8_t> rom, bool scsi, int clock);

  void power_on();
  void reset();
  void advance(int cycles);
  // Whether a program has looked at the keyboard or the mouse since the last call.
  [[nodiscard]] bool take_polled() { return std::exchange(polled_, false); }
  // Once a frame.
  void update(const emu::InputFrame& input);

  // Everything above the QL's own 256K is the board's.
  [[nodiscard]] static bool claims(std::uint32_t address) { return address >= kRam; }
  // Whether an access waits for the 68008's E clock, as the 6821's and the 6850's do.
  [[nodiscard]] static bool waits_for_e(std::uint32_t address);
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;
  std::uint8_t read(std::uint32_t address);
  void write(std::uint32_t address, std::uint8_t value);

  // The /EXTINT line that the board's chips share.
  [[nodiscard]] bool interrupt() const;

  void attach(devices::AtaImage* disk) { hard_disk_.attach(disk); }
  void set_hard_disk_protected(bool on) { hard_disk_.set_write_protected(on); }
  [[nodiscard]] bool hard_disk_busy() const { return hard_disk_.busy(); }

  std::array<devices::FloppyDrive, 2> drives{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35),
                                             devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35)};
  ParallelPrinter printer;

  [[nodiscard]] std::vector<std::uint8_t>& ram() { return ram_; }
  [[nodiscard]] emu::OnScreenKeyboard& keys() { return caps_; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const;
  void load_save_ram(std::span<const std::uint8_t> data);
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint32_t kRam = 0x40000;

  // One direction of the mouse. Its two lines are a quarter turn apart: one clocks a flip-flop that keeps the other's
  // level, so a program reads the direction and is interrupted once a step.
  struct MouseAxis {
    std::int32_t steps = 0;
    bool forwards = false; // the flip-flop
    bool line = false;
  };

  [[nodiscard]] std::uint8_t peek_register(std::uint32_t address) const;
  std::uint8_t read_register(std::uint32_t address);
  void write_register(std::uint32_t address, std::uint8_t value);
  void look_at_port();
  void move_mouse();
  void turn(MouseAxis& axis);
  void acknowledge(std::uint8_t data);
  void update_scsi();
  [[nodiscard]] std::uint8_t scsi_status() const;

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  bool scsi_;
  int clock_;
  std::int64_t time_ = 0; // in the processor's cycles
  std::int32_t microsecond_phase_ = 0;
  std::int32_t mouse_phase_ = 0;
  devices::Wd1772 controller_;
  devices::Pia6821 pia_;
  devices::Mc146818 rtc_;
  KeyboardLine keyboard_;
  ibmpc::AtKeys keys_;
  KeyCaps caps_{keys_};
  bool polled_ = false;
  devices::ScsiBusDisk hard_disk_;
  devices::ScsiInitiatorLines scsi_lines_;
  std::array<MouseAxis, 2> mouse_{};
  std::array<std::size_t, 3> mouse_buttons_{};
  std::array<std::size_t, 2> mouse_axes_{};
};

} // namespace vitrine::cores::ql
