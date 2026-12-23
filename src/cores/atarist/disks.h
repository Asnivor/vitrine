// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/atarist/acsi.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/formats/atarist/st.h"
#include "emu/media_queue.h"
#include "emu/services.h"

namespace vitrine::cores::atarist {

// The ST's disks: the DMA chip, with the WD1772 and its two floppy drives (the PSG selects a drive and side) and the
// hard disk port behind it, on the motherboard's 8 MHz clock.
class Disks final : public emu::MediaBay, public emu::DriveActivity, public emu::DriveLight {
public:
  static constexpr std::size_t kFloppyDrives = 2;

  explicit Disks(int frequency);
  void reset();
  // True when the DMA chip has had the bus.
  bool advance(int cycles, std::span<std::uint8_t> ram);
  // The Mega STE's density register: the controller at twice its speed, for 1.44 MB disks.
  void set_high_density(bool on) { controller_.set_high_density(on); }
  void select_lines(std::uint8_t value);
  // An access to one of the registers that hold the processor up.
  bool waits(unsigned offset, bool write) const;
  std::uint8_t access(unsigned offset, bool write, std::uint8_t value);
  bool intrq() const { return controller_.intrq() || acsi_.irq(); }
  void sync_state(emu::StateArchive& archive);

  bool light_on() const override { return units_[0].motor_on || units_[1].motor_on || acsi_.busy(); }
  std::string light_label() const override { return "Disk"; }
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

private:
  using Disc = std::shared_ptr<devices::StImage>;
  std::array<emu::MediaQueue<Disc>, kFloppyDrives> queues_;
  std::array<emu::MediaQueue<std::shared_ptr<devices::HardDiskImage>>, Acsi::kDisks> hard_disks_;
  devices::FloppyDrive units_[2]{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35),
                                 devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35)};
  devices::Wd1772 controller_;
  Acsi acsi_;
  std::uint32_t address_ = 0;
  unsigned remaining_ = 0;
  std::uint8_t mode_ = 0;
  bool writing_ = false;
  bool type_one_ = true;
};
} // namespace vitrine::cores::atarist
