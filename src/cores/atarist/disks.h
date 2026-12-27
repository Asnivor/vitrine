// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/atarist/acsi.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/formats/atarist/st.h"
#include "emu/media_queue.h"
#include "emu/services.h"

#include <array>
#include <utility>

namespace vitrine::cores::atarist {

// The ST's disks: the DMA chip, with the WD1772 and its two floppy drives (the PSG selects a drive and side) and the
// hard disk port behind it, on the motherboard's 8 MHz clock. The cartridge port is here too, as the last of the slots.
class Disks final : public emu::MediaBay, public emu::DriveActivity, public emu::DriveLight {
public:
  static constexpr std::size_t kFloppyDrives = 2;
  static constexpr std::size_t kCartridgeSlot = kFloppyDrives + Acsi::kDisks;
  static constexpr std::size_t kCartridgeSize = 128 * 1024;

  // With `high_density_drives`, a program too long for a 720 KB disc gets one of 1.44 MB.
  explicit Disks(int frequency, bool high_density_drives = false);
  void reset();
  // True when the DMA chip has had the bus.
  bool advance(int cycles, std::span<std::uint8_t> ram);
  // The Mega STE's density register: the controller at twice its speed, for 1.44 MB disks.
  void set_high_density(bool on) { controller_.set_high_density(on); }
  // The cycles for which the DMA chip has had the bus since last asked, which the processor waits out.
  int stolen() { return std::exchange(stolen_, 0); }
  void select_lines(std::uint8_t value);
  // An access to one of the registers that hold the processor up.
  bool waits(unsigned offset, bool write) const;
  std::uint8_t access(unsigned offset, bool write, std::uint8_t value);
  // A command to the hard disk port is under way: its bytes come one to a call of advance().
  bool hard_disk_busy() const { return acsi_.busy(); }
  bool intrq() const { return controller_.intrq() || acsi_.irq(); }
  // The DMA chip's registers, for a board with a controller of its own where the hard disk port would be (the Falcon's
  // SCSI): the mode's low byte, the direction and the address.
  std::uint8_t mode() const { return mode_; }
  bool to_disk() const { return writing_; }
  std::uint32_t dma_address() const { return address_; }
  void set_dma_address(std::uint32_t address) { address_ = address & 0xffffff; }
  // What the cartridge port gives at an offset: it floats high where nothing is.
  std::uint8_t cartridge(std::size_t offset) const {
    const auto* entry = cartridges_.current_entry();
    return entry != nullptr && offset < entry->value.size() ? entry->value[offset] : 0xff;
  }
  void sync_state(emu::StateArchive& archive);

  bool light_on() const override { return lit(0) || lit(1) || acsi_.busy(); }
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
  std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                       std::span<const emu::NamedFile> files) const override;
  std::vector<Drive> drives() const override;

private:
  [[nodiscard]] bool lit(std::size_t index) const {
    return units_[index].motor_on && controller_.selected_drive() == static_cast<int>(index);
  }
  [[nodiscard]] bool turning(std::size_t index) const;
  void burst(); // sixteen bytes have gone over the bus
  using Disc = std::shared_ptr<devices::StImage>;
  std::array<emu::MediaQueue<Disc>, kFloppyDrives> queues_;
  std::array<emu::MediaQueue<std::shared_ptr<devices::HardDiskImage>>, Acsi::kDisks> hard_disks_;
  emu::MediaQueue<std::vector<std::uint8_t>> cartridges_;
  devices::FloppyDrive units_[2]{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35),
                                 devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35)};
  devices::Wd1772 controller_;
  Acsi acsi_;
  std::uint32_t address_ = 0;
  unsigned remaining_ = 0;
  static constexpr std::uint8_t kBurst = 16;
  std::array<std::uint8_t, kBurst> fifo_{}; // bytes on their way to memory, or the last `held_` of them to the disk
  std::uint8_t held_ = 0;
  bool missed_ = false; // the controller's request came with no count left
  int stolen_ = 0;
  std::uint8_t mode_ = 0;
  bool writing_ = false;
  bool type_one_ = true;
  bool high_density_drives_ = false;
};
} // namespace vitrine::cores::atarist
