// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "emu/media_queue.h"
#include "emu/services.h"

namespace vitrine::cores::archimedes {

// A310 internal 3.5-inch drive. The IOC peripheral selects route the WD1772
// and two external latches. The controller advances in 8 MHz bus clocks.
class Floppy final : public emu::MediaBay, public emu::DriveActivity, public emu::DriveLight {
public:
  static constexpr unsigned kController = 0x03310000;
  static constexpr unsigned kLatchA = 0x03350040;
  static constexpr unsigned kLatchB = 0x03350018;
  explicit Floppy(bool super_io = false);
  // The combined chip is a later one, whose floppy controller has the 82077's commands (the Risc PC's).
  void use_82077() { pc_.i82077 = true; }

  // The drive's light, lit while its motor runs (as the drive's own LED follows its motor-on line).
  [[nodiscard]] bool light_on() const override { return drive_.motor_on; }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }
  void reset();
  void advance(unsigned clocks);
  // The 82C710 passes DRQ and INTR on only with the DOR's reset and DMA enable bits both set.
  bool drq() const { return super_io_ ? pc_.drq() && (output_ & 0x0c) == 0x0c : controller_.drq(); }
  bool intrq() const { return super_io_ ? pc_.int_pending() && (output_ & 0x0c) == 0x0c : controller_.intrq(); }
  bool ready() const { return drive_.ready() && drive_.at_speed(); }
  // the drive's /INDEX, low while the hole passes
  bool index_high() const { return !(drive_.disk && drive_.index()); }
  std::uint8_t read(unsigned address);
  void write(unsigned address, std::uint8_t value);
  void sync_state(emu::StateArchive& archive);

  std::span<const emu::MediaSlot> slots() const override;
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override;
  void select(std::size_t slot, std::optional<std::size_t> index) override;
  void remove(std::size_t slot, std::size_t index) override;
  std::vector<std::string> queue(std::size_t slot) const override;
  std::optional<std::size_t> current(std::size_t slot) const override;
  std::optional<bool> write_protected(std::size_t slot) const override;
  bool set_write_protected(std::size_t slot, bool on) override;
  std::optional<Written> written(std::size_t slot, std::size_t index) const override;
  std::vector<Drive> drives() const override;
  // A flux dump's file for each track makes one disc.
  std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                       std::span<const emu::NamedFile> files) const override;

private:
  void update_lines();
  // the 82C710's DOR names unit 0 with its motor bit set
  bool selected() const { return (output_ & 3) == 0 && (output_ & 0x10) != 0; }
  struct Disc {
    std::shared_ptr<devices::FluxDisk> disk;
    bool writable;
    bool high_density;
  };
  emu::MediaQueue<Disc> queue_;
  devices::FloppyDrive drive_{devices::FloppyDriveProfile::kFloppy35};
  devices::Wd1772 controller_;
  devices::Upd765 pc_;
  bool super_io_;
  std::uint8_t output_ = 0;
  std::uint8_t rate_ = 0;
  std::uint8_t latch_a_ = 0xff;
  std::uint8_t latch_b_ = 0;
};

} // namespace vitrine::cores::archimedes
