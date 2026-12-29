// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk (not upstream)
//               src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Hardware/Disk/ (IFloppyDiskController.cs,
//               Upd765DiskController.cs, BetaDiskController.cs)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>

namespace vitrine::cores::zx {

// A Spectrum's floppy interface: its ports, its drive, and the disk in it. The controller runs
// lazily: it is caught up to the CPU's cycle count whenever the CPU touches it.
class FloppyController {
public:
  explicit FloppyController(std::function<std::int64_t()> cycles) : cycles_(std::move(cycles)) {}
  virtual ~FloppyController() = default;

  virtual bool read_port(std::uint16_t port, int& value) = 0;
  virtual bool write_port(std::uint16_t port, std::uint8_t value) = 0;

  void insert(std::shared_ptr<devices::FluxDisk> disk) { drive_->disk = std::move(disk); }
  void eject() { drive_->disk.reset(); }
  [[nodiscard]] bool loaded() const { return drive_->disk != nullptr; }
  [[nodiscard]] devices::FluxDisk* disk() { return drive_->disk.get(); }
  [[nodiscard]] const devices::FloppyDrive& drive() const { return *drive_; }
  // The machine's second drive, where it has one.
  [[nodiscard]] virtual devices::FloppyDrive* second_drive() { return nullptr; }
  [[nodiscard]] bool motor() const { return motor_; }
  // ZXHawk's DriveLight (motor on and the controller busy), held for a few frames: a command lasts
  // milliseconds, so a light sampled once a frame would hardly ever be seen. For display only; not
  // part of the state.
  [[nodiscard]] bool drive_light() const { return motor_ && (light_frames_ > 0 || busy()); }
  void end_frame() {
    light_frames_ = busy_seen_ || busy() ? kLightFrames : std::max(light_frames_ - 1, 0);
    busy_seen_ = false;
  }

  virtual void sync_state(emu::StateArchive& ar) = 0;
  // The machine's reset line: the controller's own RESET pin is wired to it. The disk stays in.
  virtual void reset() = 0;

protected:
  template <class Fdc>
  void catch_up(Fdc& fdc) {
    std::int64_t delta = cycles_() - last_cycle_;
    last_cycle_ = cycles_();
    while (delta > 0) {
      const int step = static_cast<int>(std::min<std::int64_t>(delta, 100'000));
      fdc.clock(step);
      delta -= step;
    }
    busy_seen_ = busy_seen_ || (motor_ && busy());
  }
  [[nodiscard]] virtual bool busy() const = 0;

  std::function<std::int64_t()> cycles_;
  std::unique_ptr<devices::FloppyDrive> drive_;
  std::int64_t last_cycle_ = 0;
  bool motor_ = false;

private:
  static constexpr int kLightFrames = 5;
  bool busy_seen_ = false;
  int light_frames_ = 0;
};

// The +3: a uPD765A at &2FFD (status) and &3FFD (data); &1FFD bit 3 is the motor. One EME-156.
class Plus3Disk final : public FloppyController {
public:
  // `three_and_a_half`: a 3.5" 80-track double-sided drive A instead of the 3" EME-150.
  Plus3Disk(std::function<std::int64_t()> cycles, std::int64_t clock_hz, bool three_and_a_half = false);
  // Drive A's mechanism: a 3" drive takes a 3.5" drive's place while an 80-track image is in it (the
  // core decides, from the image; the user's drive setting stays as it is).
  void set_three_and_a_half(bool on);
  [[nodiscard]] bool three_and_a_half() const { return three_and_a_half_; }
  bool read_port(std::uint16_t port, int& value) override;
  bool write_port(std::uint16_t port, std::uint8_t value) override;
  void sync_state(emu::StateArchive& ar) override;
  void reset() override;

private:
  [[nodiscard]] bool busy() const override { return fdc_.active(); }
  devices::Upd765 fdc_;
  bool three_and_a_half_ = false;
};

// The Pentagon's Beta 128: a WD1793 at &1F/&3F/&5F/&7F and the system latch at &FF, visible only
// while TR-DOS is paged in. One 3.5" (or 5.25") drive.
class BetaDisk final : public FloppyController {
public:
  BetaDisk(std::function<std::int64_t()> cycles, std::int64_t clock_hz, bool five_quarter_inch);
  bool read_port(std::uint16_t port, int& value) override;
  bool write_port(std::uint16_t port, std::uint8_t value) override;
  void sync_state(emu::StateArchive& ar) override;
  void reset() override;

private:
  [[nodiscard]] bool busy() const override { return fdc_.busy(); }
  devices::Wd1772 fdc_; // as a WD1793
  std::uint8_t system_ = 0;
};

// The Elwro 800 Junior's: a uPD765A at &EE (status) and &EF (data), and a latch at &F1: bits 0 and 1 the two drives'
// motors, bit 2 the controller's TC, bit 3 low its RESET. Two 5.25" drives of 80 tracks.
class ElwroDisk final : public FloppyController {
public:
  ElwroDisk(std::function<std::int64_t()> cycles, std::int64_t clock_hz);
  [[nodiscard]] devices::FloppyDrive* second_drive() override { return &second_; }
  bool read_port(std::uint16_t port, int& value) override;
  bool write_port(std::uint16_t port, std::uint8_t value) override;
  void sync_state(emu::StateArchive& ar) override;
  void reset() override;

private:
  [[nodiscard]] bool busy() const override { return fdc_.active(); }
  void write_latch(std::uint8_t value);
  devices::Upd765 fdc_;
  devices::FloppyDrive second_{devices::FloppyDriveProfile::kFloppy525};
  std::uint8_t latch_ = 0;
};

} // namespace vitrine::cores::zx
